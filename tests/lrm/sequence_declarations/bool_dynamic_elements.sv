// 16.6: an assertion outside procedural code may reference elements of dynamic arrays, and
// a sampled element outlives its removal from the array.
module top;
  bit clk;
  int n;
  int q[$] = '{0, 0};
  int d[] = '{0, 0};
  int m[int] = '{7: 0};
  int q_tick, d_tick, m_tick;

  cover property (@(posedge clk) q[0] == 2) q_tick = n;
  cover property (@(posedge clk) d[0] == 2) d_tick = n;
  cover property (@(posedge clk) m[7] == 2) m_tick = n;

  // Every index stays valid, but now selects a new element.
  always @(posedge clk) begin
    void'(q.pop_front());
    d = new[1];
    m.delete(7);
    m[7] = 0;
  end

  initial begin
    for (n = 1; n <= 3; n++) begin
      q = '{n, 0};
      d = '{n, 0};
      m[7] = n;
      #5 clk = 1;
      #5 clk = 0;
    end
    $display("queue: tick %0d", q_tick);
    $display("dynamic array: tick %0d", d_tick);
    $display("associative array: tick %0d", m_tick);
  end
endmodule
