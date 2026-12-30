// The position of a slice can be variable (7.4.5), so a state variable selects at each call
// which elements are in the unique group (18.5.4).
module t;
  class C;
    rand bit [1:0] a[4];
    int first;
    constraint u { unique {a[first +: 2]}; }
  endclass

  C c;
  bit failed, low_equal, high_equal;

  initial begin
    c = new;
    for (int k = 0; k <= 2; k += 2) begin
      c.first = k;
      failed = 0;
      low_equal = 0;
      high_equal = 0;
      repeat (1000) begin
        if (c.randomize() != 1) failed = 1;
        if (c.a[0] == c.a[1]) low_equal = 1;
        if (c.a[2] == c.a[3]) high_equal = 1;
      end
      $display("first %0d: failed %0d, a[0] equals a[1] %0d, a[2] equals a[3] %0d",
               k, failed, low_equal, high_equal);
    end
  end
endmodule
