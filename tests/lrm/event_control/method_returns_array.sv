// 9.4.2: a method in an event expression returns a singular value.
class Meter;
  typedef int pair_t [2];
  pair_t pair;

  function pair_t both();
    return pair;
  endfunction

  function int total();
    pair_t t;
    t = both();
    return t[0] + t[1];
  endfunction
endclass

module top;
  Meter m = new;

  always @(m.both()) $display("change at %0d", $time);

  initial #1 m.pair[1] = 4;
endmodule
