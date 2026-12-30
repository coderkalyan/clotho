// 18.12, 18.3: an enum argument only takes the values of named constants, with a
// constraint block or without one.
module top;
  typedef enum bit [7:0] {RED = 3, GREEN = 77, BLUE = 200} color_t;
  color_t c;
  int     unnamed;
  bit     red, green, blue;

  initial begin
    repeat (200) begin
      void'(std::randomize(c));
      case (c)
        RED:     red = 1;
        GREEN:   green = 1;
        BLUE:    blue = 1;
        default: unnamed++;
      endcase
    end
    $display("unnamed=%0d", unnamed);
    $display("red=%b green=%b blue=%b", red, green, blue);
    {red, green, blue} = '0;
    repeat (200) begin
      void'(std::randomize(c) with { c != RED; });
      case (c)
        RED:     red = 1;
        GREEN:   green = 1;
        BLUE:    blue = 1;
        default: unnamed++;
      endcase
    end
    $display("unnamed=%0d", unnamed);
    $display("red=%b green=%b blue=%b", red, green, blue);
  end
endmodule
