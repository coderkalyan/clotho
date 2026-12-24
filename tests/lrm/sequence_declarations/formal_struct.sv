// F.4: a member of a packed struct formal may be selected whatever its actual.
module top;
  typedef struct packed {
    logic v;
    logic [2:0] d;
  } packet_t;

  bit clk;
  logic v;
  logic [2:0] d;
  int n;
  bit [1:3] v_hit, d_hit;

  sequence sv(packet_t x);
    x.v;
  endsequence

  sequence sd(packet_t x);
    x.d == 5;
  endsequence

  cover property (@(posedge clk) sv({v, d})) v_hit[n] = 1;
  cover property (@(posedge clk) sd({v, d})) d_hit[n] = 1;

  initial begin
    for (n = 1; n <= 3; n++) begin
      v = (n == 1);
      d = (n == 2) ? 5 : 2;
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("x.v:      %b", v_hit);
    $display("x.d == 5: %b", d_hit);
  end
endmodule
