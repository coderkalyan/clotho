// A label on a foreach loop names the implicit block around the whole loop, so
// disabling it ends the iteration over every dimension (9.3.5, 12.7.3).
module top;
  int a [2][2];

  initial begin
    lp: foreach (a[i, j]) begin
      $display("element %0d %0d", i, j);
      if (i == 0 && j == 1)
        disable lp;
    end
    $display("after loop");
  end
endmodule
