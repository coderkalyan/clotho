// Every final procedure of a module runs. Their order is arbitrary, so whichever
// is last prints the sum.
module top;
  int done = 0;
  int sum = 0;

  initial #5 $finish;

  final begin
    sum += 1;
    done++;
    if (done == 2) $display("sum=%0d", sum);
  end

  final begin
    sum += 10;
    done++;
    if (done == 2) $display("sum=%0d", sum);
  end
endmodule
