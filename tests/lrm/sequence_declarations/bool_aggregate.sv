// 16.6, 6.24.3: an array, structure or string may be the whole expression. It is true if
// its bits, packed together, are true.
module top;
  typedef struct {
    bit a;
    bit b;
  } pair_t;

  bit clk;
  pair_t s;
  logic v [2];
  int q[$];
  string str;
  int n;
  bit [1:4] s_hit, v_hit, q_hit, str_hit;

  cover property (@(posedge clk) s) s_hit[n] = 1;
  cover property (@(posedge clk) v) v_hit[n] = 1;
  cover property (@(posedge clk) q) q_hit[n] = 1;
  cover property (@(posedge clk) str) str_hit[n] = 1;

  initial begin
    for (n = 1; n <= 4; n++) begin
      case (n)
        1: begin s = '{0, 0}; v = '{0, 0};    q = {};     str = "";  end
        2: begin s = '{0, 1}; v = '{0, 1};    q = {0};    str = "0"; end
        3: begin s = '{1, 0}; v = '{1'bx, 0}; q = {0, 5}; str = "";  end
        4: begin s = '{0, 0}; v = '{1'bx, 1}; q = {};     str = "a"; end
      endcase
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("structure: %b", s_hit);
    $display("array:     %b", v_hit);
    $display("queue:     %b", q_hit);
    $display("string:    %b", str_hit);
  end
endmodule
