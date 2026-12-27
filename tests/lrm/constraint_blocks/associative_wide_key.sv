// The loop variable has the 64-bit index type, so the key is not truncated.
module top;
  class C;
    rand longint x;
    bit m[longint];
    constraint c { foreach (m[k]) x == k; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    c.m[64'h0000_0001_0000_0005] = 1;
    ok = c.randomize();
    $display("ok=%0d x=%h", ok, c.x);
  end
endmodule
