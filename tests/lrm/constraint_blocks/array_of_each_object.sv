// Two objects of one class iterate over their own arrays.
module top;
  class C;
    rand bit [2:0] x;
    int q[$];
    constraint c { foreach (q[i]) x != q[i]; }
  endclass

  C c1, c2;
  bit [7:0] seen1, seen2;
  int fails;

  initial begin
    c1 = new;
    c2 = new;
    c1.q = {1};
    c2.q = {2, 3};
    repeat (400) begin
      if (c1.randomize() != 1) fails++;
      if (c2.randomize() != 1) fails++;
      seen1[c1.x] = 1;
      seen2[c2.x] = 1;
    end
    $display("fails=%0d seen1=%b seen2=%b", fails, seen1, seen2);
  end
endmodule
