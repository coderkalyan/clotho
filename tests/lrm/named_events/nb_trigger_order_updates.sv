// 15.5.1, 4.6 b), 9.4.5: ->> and nonblocking assignments take effect in one order.
module t;
   event e, f;
   logic a = 0;
   logic m [2] = '{0, 0};
   int p [3];
   initial begin
      p = '{0, 0, 0};
      p[0] <= @(e) 1;
      p[0] <= @(posedge a) 2;
      p[1] <= @(posedge a) 1;
      p[1] <= @(f) 2;
      p[2] <= @(f) 1;
      p[2] <= @(posedge m[0]) 2;
      #1 ->> e;
      a <= 1;
      ->> f;
      m[0] <= 1;
      #1 $display("trigger first %0d %0d %0d", p[0], p[1], p[2]);

      a = 0;
      m[0] = 0;
      p = '{0, 0, 0};
      p[0] <= @(posedge m[0]) 1;
      p[0] <= @(f) 2;
      p[1] <= @(f) 1;
      p[1] <= @(posedge a) 2;
      p[2] <= @(posedge a) 1;
      p[2] <= @(e) 2;
      #1 m[0] <= 1;
      ->> f;
      a <= 1;
      ->> e;
      #1 $display("update first %0d %0d %0d", p[0], p[1], p[2]);
   end
endmodule
