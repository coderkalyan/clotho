// 18.12, 18.5.9: repeated calls with the same constraint choose among all of
// the legal values.
module top;
  int       v, outside;
  bit [7:0] seen;

  initial begin
    repeat (1000) begin
      void'(std::randomize(v) with { v inside {[0:7]}; });
      if (v < 0 || v > 7) outside++;
      else seen[v] = 1;
    end
    $display("outside=%0d seen=%b", outside, seen);
  end
endmodule
