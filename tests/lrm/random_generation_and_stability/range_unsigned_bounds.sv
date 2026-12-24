// 18.13.2: the bounds are compared as unsigned numbers. This range holds two
// values, one on each side of the sign bit.
module top;
  int unsigned v;
  int          outside;
  bit          low, high;

  initial begin
    repeat (200) begin
      v = $urandom_range(32'h8000_0000, 32'h7FFF_FFFF);
      case (v)
        32'h7FFF_FFFF: low = 1;
        32'h8000_0000: high = 1;
        default:       outside++;
      endcase
    end
    $display("outside=%0d low=%b high=%b", outside, low, high);
  end
endmodule
