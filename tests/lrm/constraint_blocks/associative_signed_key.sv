// The loop variable has the signed index type, so the key -3 is negative and
// keeps its sign when it is compared with the random variable.
module top;
  class C;
    rand int x;
    bit m[byte];
    constraint c { foreach (m[k]) if (k < 0) x == k; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.m[-3] = 1;
    c.m[2] = 1;
    ok = c.randomize();
    $display("ok=%0d x=%0d", ok, c.x);
  end
endmodule
