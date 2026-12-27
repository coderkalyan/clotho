module top;
  class C;
    rand bit [2:0] x;
    int q[$] = {1, 2};
    constraint c {
      foreach (q[q]) x != 3;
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
