// A character has the signed type byte, so 8'hC8 is -56.
module top;
  class C;
    rand int x;
    string s = "\xC8";
    constraint c { foreach (s[i]) x == s[i]; }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d x=%0d", ok, c.x);
  end
endmodule
