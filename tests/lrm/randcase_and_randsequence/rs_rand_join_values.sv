// 18.17.7: returned values are stored by the place of the production in the
// rule, not by the order in which rand join generated them.
module top;
  int started, swapped, wrong;

  initial begin
    repeat (200) begin
      started = 0;
      randsequence (main)
        main          : rand join v(10) v(20) := 1
                        { if (v[1] != 10 || v[2] != 20) wrong++; }
                      ;
        int v (int n) : { if (started == 0) started = n; return n; } ;
      endsequence
      if (started == 20)
        swapped++;
    end
    $display("second generated first: %0d", swapped > 0);
    $display("values out of place: %0d", wrong);
  end
endmodule
