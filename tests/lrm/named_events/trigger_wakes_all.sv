// 15.5.1: -> unblocks every process waiting on the event, however many there
// are and in whichever way they wait.
module t;
   event e, other, f;
   bit w[100];
   int n_forked, n_always1, n_always2, n_list, n_state, n_nonblocking;
   always @e n_always1++;
   always @e n_always2++;
   initial @(other or e) n_list++;
   initial wait (e.triggered) n_state++;
   initial ->> @(e) f;
   always @f n_nonblocking++;
   initial begin
      for (int i = 0; i < 100; i++)
         fork
            automatic int k = i;
            @e w[k] = 1;
         join_none
      #1 -> e;
      #1 -> e;
      #1;
      foreach (w[i]) if (w[i]) n_forked++;
      $display("forked: %0d", n_forked);
      $display("always: %0d %0d", n_always1, n_always2);
      $display("list: %0d", n_list);
      $display("state: %0d", n_state);
      $display("nonblocking: %0d", n_nonblocking);
   end
endmodule
