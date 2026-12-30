// All values in a set are equally likely, also those that several members contain. A value, a
// tolerance range of each kind and a plain range together contain 2 to 6 (18.5.3, 11.4.13).
module t;
  class C;
    rand bit [2:0] x;
    constraint c { x inside {3, [3 +/- 1], [4 +%- 25], [5:6]}; }
  endclass

  C c;
  int count[8];
  bit failed, skewed;

  initial begin
    c = new;
    repeat (5000) begin
      if (c.randomize() != 1) failed = 1;
      count[c.x]++;
    end
    foreach (count[i])
      if (i >= 2 && i <= 6) begin
        if (count[i] <= 800 || count[i] >= 1200) skewed = 1;
      end
      else if (count[i] != 0) failed = 1;
    $display("failed: %0d", failed);
    if (skewed) $display("uniform: wrong");
    else $display("uniform: ok");
  end
endmodule
