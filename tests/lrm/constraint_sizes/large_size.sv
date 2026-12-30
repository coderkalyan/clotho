// The array gets 1000 elements, and the loop constrains every one of them.
module top;
  class C;
    rand bit [15:0] d[];
    constraint sizes { d.size() == 1000; }
    constraint elements { foreach (d[i]) d[i] == i; }
  endclass

  C c;
  int ok, wrong;

  initial begin
    c = new;
    ok = c.randomize();
    for (int i = 0; i < c.d.size(); i++) if (c.d[i] != i) wrong++;
    $display("ok=%0d size=%0d wrong=%0d", ok, c.d.size(), wrong);
  end
endmodule
