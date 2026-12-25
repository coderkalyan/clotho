// 15.5.1, 4.6 b), 10.4.2: ->> @(edge) triggers in the order of the nonblocking updates
// that make the edges.
module t;
   event e1, e2, f1, f2;
   logic a = 0;
   logic m [2] = '{0, 0};
   int x = 0, y = 0;
   initial begin
      x <= @(e1) 1;
      x <= @(e2) 2;
      ->> @(posedge a) e1;
      ->> @(posedge m[0]) e2;
      #1 a <= 1;
      m[0] <= 1;
      #1 $display("variable, element %0d", x);

      a = 0;
      m[0] = 0;
      y <= @(f1) 1;
      y <= @(f2) 2;
      ->> @(posedge m[0]) f1;
      ->> @(posedge a) f2;
      #1 m[0] <= 1;
      a <= 1;
      #1 $display("element, variable %0d", y);
   end
endmodule
