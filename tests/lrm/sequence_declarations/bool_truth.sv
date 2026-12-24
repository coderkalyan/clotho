// 16.6: an expression is false if it is x, z or 0, and true otherwise.
module top;
  bit clk;
  logic s;
  logic [3:0] v;
  real r;
  bit [127:0] w;
  int n;
  logic [1:5] ts = 5'b01xz1;
  bit [1:5] s_hit, v_hit, r_hit, w_hit;

  cover property (@(posedge clk) s) s_hit[n] = 1;
  cover property (@(posedge clk) v) v_hit[n] = 1;
  cover property (@(posedge clk) r) r_hit[n] = 1;
  cover property (@(posedge clk) w) w_hit[n] = 1;

  initial begin
    for (n = 1; n <= 5; n++) begin
      s = ts[n];
      case (n)
        2: v = 4'b0010;
        3: v = 4'b1000;
        4: v = 4'b1x00;
        default: v = 4'b0000;
      endcase
      case (n)
        2: r = 0.25;
        3: r = 2.0;
        default: r = 0.0;
      endcase
      w = 0;
      w[100] = (n == 2);
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("scalar:      %b", s_hit);
    $display("vector:      %b", v_hit);
    $display("real:        %b", r_hit);
    $display("wide vector: %b", w_hit);
  end
endmodule
