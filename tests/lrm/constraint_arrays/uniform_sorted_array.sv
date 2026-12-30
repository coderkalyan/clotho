// The solutions are the sets of 8 different bytes, about 4e14 of them. If they
// are equally probable, the smallest value has the mean 257/9 - 1 = 27.6 and the
// largest 255 - 27.6 = 227.4. If a[0] were chosen first, its mean would be 124.
module top;
  class C;
    rand bit [7:0] a[8];
    constraint c { foreach (a[i]) i > 0 -> a[i] > a[i - 1]; }
  endclass

  // The standard deviation of one value is 25, so that of the mean of 1000 is
  // 0.8. The limits are more than 5 away from the expected means.
  C c;
  int fails, unsorted, sum_first, sum_last;

  initial begin
    c = new;
    repeat (1000) begin
      if (c.randomize() != 1) fails++;
      for (int i = 1; i < 8; i++) if (c.a[i] <= c.a[i - 1]) unsorted++;
      sum_first += c.a[0];
      sum_last += c.a[7];
    end
    $display("fails=%0d unsorted=%0d", fails, unsorted);
    if (sum_first > 22000 && sum_first < 33000) $display("a[0]: ok");
    else $display("a[0]: wrong");
    if (sum_last > 222000 && sum_last < 233000) $display("a[7]: ok");
    else $display("a[7]: wrong");
  end
endmodule
