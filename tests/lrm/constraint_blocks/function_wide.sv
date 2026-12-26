// Arguments and results of functions in constraints can be wider than 64 bits (18.5.11).
module t;
  class C;
    rand bit [127:0] a, x;
    function bit [127:0] exchange(bit [127:0] v);
      return {v[63:0], v[127:64]};
    endfunction
    constraint c { x == exchange(a); }
  endclass

  C c;
  int failures;
  bit wrong;
  bit [127:0] ones;

  // A bit of x stays 0 in all 200 calls with probability below 1e-57.
  initial begin
    c = new;
    repeat (200) begin
      if (c.randomize() != 1) failures++;
      if (c.x[63:0] != c.a[127:64] || c.x[127:64] != c.a[63:0]) wrong = 1;
      ones |= c.x;
    end
    $display("failures: %0d", failures);
    $display("values: %s", wrong ? "wrong" : "ok");
    $display("bits of x seen: %h", ones);
  end
endmodule
