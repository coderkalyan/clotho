module top;
  class C;
    rand bit [2:0] x;
    bit a[2][3];
    constraint c {
      foreach (a[i, j, k]) x != i + j;
    }
  endclass

  C c;
  int ok;

  initial begin
    c = new;
    ok = c.randomize();
    $display("ok=%0d", ok);
  end
endmodule
