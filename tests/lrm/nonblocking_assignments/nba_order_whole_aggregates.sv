// 4.6 b), 10.4.2, 9.4.5: updates of a whole structure, a whole array and a variable
// have one order.
module top;
  typedef struct {
    logic f;
    int n;
  } rec_t;

  rec_t s = '{0, 0};
  rec_t s_one = '{1, 7};
  logic m [3] = '{0, 0, 0};
  logic m_one [3] = '{1, 1, 1};
  logic a = 0;
  int p = 0, q = 0, r = 0, t = 0;

  initial begin
    p <= @(posedge s.f) 1;
    p <= @(posedge a) 2;
    q <= @(posedge a) 1;
    q <= @(posedge m[2]) 2;
    #1 s <= s_one;
    a <= 1;
    m <= m_one;
    #1 $display("structure, variable, array %0d %0d", p, q);

    s = '{0, 0};
    m = '{0, 0, 0};
    a = 0;
    r <= @(posedge m[2]) 1;
    r <= @(posedge a) 2;
    t <= @(posedge a) 1;
    t <= @(posedge s.f) 2;
    #1 m <= m_one;
    a <= 1;
    s <= s_one;
    #1 $display("array, variable, structure %0d %0d", r, t);
  end
endmodule
