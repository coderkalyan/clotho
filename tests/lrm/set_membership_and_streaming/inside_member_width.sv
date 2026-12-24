// 11.4.13 with 11.4.6 and 11.8.2: a member takes the width of its comparison, before it is evaluated.
module top;
  logic [3:0] a = 4'd8;
  logic [3:0] b = 4'd8;
  logic [3:0] ones = 4'hF;
  logic [7:0] v;
  initial begin
    v = 8'd16;
    $display("carry in a value %b", v inside {a + b});
    v = 8'd5;
    $display("carry in a bound %b", v inside {[a + b:8'd20]});
    $display("unsized ones %b", ones inside {'1});
    // Ruling on 11.4.13: the left operand too is sized for each comparison by itself.
    $display("left carry kept for an 8-bit member %b", (a + b) inside {8'd16, 4'd1});
    $display("left carry lost for a 4-bit member %b", (a + b) inside {8'd1, 4'd0});
  end
endmodule
