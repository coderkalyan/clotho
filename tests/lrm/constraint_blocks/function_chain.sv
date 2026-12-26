// z is an argument for y, and y is an argument for x: there are three priorities (18.5.11).
module t;
  class C;
    rand bit [3:0] x, y;
    rand bit [1:0] z;
    function bit [3:0] plus_one(bit [3:0] v);
      return v + 1;
    endfunction
    constraint c {
      x == plus_one(y);
      y == plus_one(z);
    }
  endclass

  C c;
  int failures;
  bit values_ok;
  bit [3:0] seen;

  // A value of z is missing after 1000 calls with probability below 1e-120.
  initial begin
    c = new;
    values_ok = 1;
    repeat (1000) begin
      if (c.randomize() != 1) failures++;
      if (c.y != c.z + 1 || c.x != c.z + 2) values_ok = 0;
      seen[c.z] = 1;
    end
    $display("failures: %0d", failures);
    $display("values: %s", values_ok ? "ok" : "wrong");
    $display("z seen: %b", seen);
  end
endmodule
