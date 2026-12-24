// 16.12.22, 16.12.9: the antecedent of #=# may admit only empty matches, and that
// of #-# may admit them beside nonempty ones, as for |=> and |->.
module top;
  bit clk, a, b;
  int f_nonoverlapped, f_overlapped;

  assert property (@(posedge clk) a[*0] #=# b) else f_nonoverlapped++;
  assert property (@(posedge clk) a[*0:1] #-# b) else f_overlapped++;

  // One tick, which starts an attempt of each that also ends at it.
  task run(bit a_value, bit b_value);
    f_nonoverlapped = 0;
    f_overlapped = 0;
    a = a_value;
    b = b_value;
    #5 clk = 1;
    #5 clk = 0;
    $display("a=%b b=%b: nonoverlapped fail=%0d, overlapped fail=%0d",
             a, b, f_nonoverlapped, f_overlapped);
  endtask

  initial begin
    run(1'b0, 1'b0);
    run(1'b0, 1'b1);
    run(1'b1, 1'b0);
    run(1'b1, 1'b1);
    $finish;
  end
endmodule
