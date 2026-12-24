// 13.4.3, 12.7.2, 6.12.1: a repeat count means the same at elaboration: a real
// one is rounded, and a negative one or one with x or z bits is zero.
module t;
  function automatic int real_runs(real count);
    int runs;
    runs = 0;
    repeat (count) begin
      runs++;
      if (runs == 5) break;
    end
    return runs;
  endfunction

  function automatic int int_runs(int count);
    int runs;
    runs = 0;
    repeat (count) begin
      runs++;
      if (runs == 5) break;
    end
    return runs;
  endfunction

  function automatic int logic_runs(logic [3:0] count);
    int runs;
    runs = 0;
    repeat (count) begin
      runs++;
      if (runs == 5) break;
    end
    return runs;
  endfunction

  localparam int BELOW_HALF = real_runs(2.4);
  localparam int HALF = real_runs(2.5);
  localparam int NEAR_ZERO = real_runs(0.4);
  localparam int NEGATIVE_REAL = real_runs(-2.7);
  localparam int ZERO = int_runs(0);
  localparam int NEGATIVE = int_runs(-2);
  localparam int ALL_X = logic_runs(4'bxxxx);
  localparam int ALL_Z = logic_runs(4'bzzzz);
  localparam int PARTLY_X = logic_runs(4'b001x);

  initial begin
    $display("2.4 ran %0d", BELOW_HALF);
    $display("2.5 ran %0d", HALF);
    $display("0.4 ran %0d", NEAR_ZERO);
    $display("-2.7 ran %0d", NEGATIVE_REAL);
    $display("0 ran %0d", ZERO);
    $display("-2 ran %0d", NEGATIVE);
    $display("x ran %0d", ALL_X);
    $display("z ran %0d", ALL_Z);
    $display("partly x ran %0d", PARTLY_X);
  end
endmodule
