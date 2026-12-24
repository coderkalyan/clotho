// 18.12, 18.4: a real variable can be an argument, and takes values between
// the integers.
module top;
  real r;
  int  failed, outside;

  initial begin
    repeat (50) begin
      if (std::randomize(r) with { r > 1.0; r < 1.5; } != 1) failed++;
      if (!(r > 1.0 && r < 1.5)) outside++;
    end
    $display("failed=%0d outside=%0d", failed, outside);
  end
endmodule
