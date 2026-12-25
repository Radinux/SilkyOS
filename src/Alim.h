#pragma once

void alimDemarrage();   // Tout début de setup() : libère les broches, et se rendort si la batterie est toujours vide
void alimTick();        // Dans loop() : 0 % tenu 30 s → message, puis sommeil profond
