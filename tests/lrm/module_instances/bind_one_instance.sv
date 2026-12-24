// 23.11: the second form of bind names one instance and inserts into that one only. The
// instance can be an element of an array: b is 2 and u[1] is 4.
module tgt;
  int id;
endmodule

module mon(input integer id);
  initial begin
    #1;
    #id $display("bound into %0d", id);
  end
endmodule

module top;
  tgt a();
  tgt b();
  tgt u[0:2]();
  initial begin
    a.id = 1;
    b.id = 2;
    u[0].id = 3;
    u[1].id = 4;
    u[2].id = 5;
  end
endmodule

bind top.b mon chk(id);
bind top.u[1] mon chk(id);
