// 4.6 b), 10.4.2, 9.4.5: updates of different kinds of variable are performed in one
// execution order, in every time step. Each p[k] is 2 if its two releases came in order.
interface bus;
  logic s = 0;
endinterface

module leaf;
  logic s = 0;
endmodule

module top;
  typedef struct {
    logic f;
    int n;
  } rec_t;

  bus b ();
  virtual bus h = b;
  leaf u ();
  logic a = 0;
  logic [7:0] v = 8'h00;
  logic m [4] = '{0, 0, 0, 0};
  rec_t s = '{0, 0};
  int i = 1;
  int p [5];

  task clear;
    p = '{default: 0};
    b.s = 0;
    u.s = 0;
    a = 0;
    v = 8'h00;
    m[1] = 0;
    s.f = 0;
  endtask

  initial begin
    for (int n = 1; n <= 2; n++) begin
      clear();
      p[0] <= @(posedge v[3]) 1;
      p[0] <= @(posedge b.s) 2;
      p[1] <= @(posedge b.s) 1;
      p[1] <= @(posedge a) 2;
      p[2] <= @(posedge a) 1;
      p[2] <= @(posedge m[1]) 2;
      p[3] <= @(posedge m[1]) 1;
      p[3] <= @(posedge u.s) 2;
      p[4] <= @(posedge u.s) 1;
      p[4] <= @(posedge s.f) 2;
      #1;
      v[3] <= 1;
      h.s <= 1;
      a <= 1;
      m[i] <= 1;
      u.s <= 1;
      s.f <= 1;
      #1 $display("forward %0d %0d %0d %0d %0d", p[0], p[1], p[2], p[3], p[4]);

      clear();
      p[0] <= @(posedge s.f) 1;
      p[0] <= @(posedge u.s) 2;
      p[1] <= @(posedge u.s) 1;
      p[1] <= @(posedge m[1]) 2;
      p[2] <= @(posedge m[1]) 1;
      p[2] <= @(posedge a) 2;
      p[3] <= @(posedge a) 1;
      p[3] <= @(posedge b.s) 2;
      p[4] <= @(posedge b.s) 1;
      p[4] <= @(posedge v[3]) 2;
      #1;
      s.f <= 1;
      u.s <= 1;
      m[i] <= 1;
      a <= 1;
      h.s <= 1;
      v[3] <= 1;
      #1 $display("backward %0d %0d %0d %0d %0d", p[0], p[1], p[2], p[3], p[4]);
    end
  end
endmodule
