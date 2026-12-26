// LRM 15.5.1: each `->>` creates an update event of its own, so two of them in one time step
// trigger the event twice.
module top;
  event e, never;
  event none = null;
  int one = 0, two = 0, three = 0, late = 0;

  initial begin
    one   <= repeat (1) @(e) 1;
    two   <= repeat (2) @(e) 1;
    three <= repeat (3) @(e) 1;
    ->> e;
    ->> none;
    ->> e;
    #1 $display("%0d %0d %0d", one, two, three);
    late <= repeat (3) @(never) 1;
    ->> #1 never;
    ->> #1 never;
    ->> #0 e;
    #1 ->> never;
    #1 $display("%0d %0d", three, late);
  end
endmodule
