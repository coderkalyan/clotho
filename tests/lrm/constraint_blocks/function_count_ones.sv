// A function in a constraint receives the new value of a random argument, and its result
// restricts the other variable (18.5.11, example count_ones).
module t;
  class C;
    rand bit [9:0] v;
    rand int length;
    function int count_ones(bit [9:0] w);
      for (count_ones = 0; w != 0; w = w >> 1)
        count_ones += w & 1'b1;
    endfunction
    constraint c1 { length == count_ones(v); }
  endclass

  C c;
  int failures;
  bit wrong;
  bit [9:0] ones;

  // A bit of v stays 0 in all 1000 calls with probability below 1e-299.
  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) failures++;
      if (c.length != $countones(c.v)) wrong = 1;
      ones |= c.v;
    end
    $display("failures: %0d", failures);
    $display("length: %s", wrong ? "wrong" : "ok");
    $display("bits of v seen: %b", ones);
  end
endmodule
