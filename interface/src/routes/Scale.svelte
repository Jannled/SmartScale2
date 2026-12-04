<script lang="ts">
	import { onMount } from 'svelte';
	import { user } from '$lib/stores/user';
	import { page } from '$app/state';
	import { notifications } from '$lib/components/toasts/notifications';
	import SettingsCard from '$lib/components/SettingsCard.svelte';
	import Light from '~icons/tabler/bulb';
	import Save from '~icons/tabler/device-floppy';
	import Loader from '~icons/tabler/loader-2';
	import { socket } from '$lib/stores/socket';
	import type { ScaleState } from '$lib/types/models';

	let scaleState: ScaleState = $state({
		weight: -42.0
	});

	async function getWeight() {
		try {
			const response = await fetch('/rest/scaleState', {
				method: 'GET',
				headers: {
					Authorization: page.data.features.security ? 'Bearer ' + $user.bearer_token : 'Basic',
					'Content-Type': 'application/json'
				}
			});
			const json_resp = await response.json();
			scaleState.weight = json_resp['weight'];
		} catch (error) {
			console.error('Error:', error);
		}
		return;
	}

	onMount(() => {
		socket.on<ScaleState>('scale', (data) => {
			scaleState = data;
		});
		getWeight();
	});

	let tarePending = $state(false);

	async function tare() {
		if (tarePending) return;
		tarePending = true;
		try {
			const response = await fetch('/rest/scale/tare', {
				method: 'POST',
				headers: {
					Authorization: page.data.features.security ? 'Bearer ' + $user.bearer_token : 'Basic'
				}
			});
			if (response.ok) {
				notifications.success('Tare scheduled.', 3000);
			} else {
				notifications.error('Tare not authorized.', 3000);
			}
		} catch (error) {
			console.error('Error:', error);
			notifications.error('Tare failed.', 3000);
		} finally {
			tarePending = false;
		}
	}
</script>

<SettingsCard collapsible={false}>
	{#snippet icon()}
		<Light class="lex-shrink-0 mr-2 h-6 w-6 self-end" />
	{/snippet}

	{#snippet title()}
		<span>Scale State</span>
	{/snippet}
	<div class="w-full">
		<h1 class="text-xl font-semibold">Weight</h1>

		<span class="block text-5xl font-bold text-right">{scaleState.weight.toFixed(1)}g</span>
		<div class="grow"></div>
		<button class="btn btn-primary inline-flex items-center" onclick={tare} disabled={tarePending}
			>{#if tarePending}
				<Loader class="mr-2 h-5 w-5 animate-spin" />
			{:else}
				<Save class="mr-2 h-5 w-5" />
			{/if}<span>Tare</span></button
		>
	</div>
</SettingsCard>