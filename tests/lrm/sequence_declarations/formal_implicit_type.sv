// 16.8: a formal declared with only a range or a signing is typed, with logic elements.
module top;
  bit clk;
  logic [7:0] v;
  int n;
  bit [1:4] range_hit, next_hit, signed_hit, x_hit;

  sequence s_range([3:0] x);
    x == 1;
  endsequence

  // y has the type of x.
  sequence s_next([3:0] x, y);
    y == 1;
  endsequence

  sequence s_signed(signed [3:0] x);
    x == -1;
  endsequence

  sequence s_x([3:0] x);
    x === 4'bxxxx;
  endsequence

  cover property (@(posedge clk) s_range(v)) range_hit[n] = 1;
  cover property (@(posedge clk) s_next(v, v)) next_hit[n] = 1;
  cover property (@(posedge clk) s_signed(v)) signed_hit[n] = 1;
  cover property (@(posedge clk) s_x(v)) x_hit[n] = 1;

  initial begin
    for (n = 1; n <= 4; n++) begin
      case (n)
        1: v = 8'h11;
        2: v = 8'h0F;
        3: v = 8'h1x;
        4: v = 8'h10;
      endcase
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("range:            %b", range_hit);
    $display("following formal: %b", next_hit);
    $display("signed range:     %b", signed_hit);
    $display("x is kept:        %b", x_hit);
  end
endmodule
