// 9.4.2: the members that matter include those a method reaches through another
// method, and elements of an array member.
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

  always @(m.total()) $display("change at %0d", $time);

  initial begin
    #1 m.pair[1] = 4;
    #1 m.pair[0] = 3;
  end
endmodule
