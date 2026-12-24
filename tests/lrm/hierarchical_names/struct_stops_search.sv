// 23.8 b: the x of mid has a structure s, so the search ends there although s has no m.
module full;
  struct { int m; } s = '{5};
endmodule

module other;
  struct { int k; } s = '{6};
endmodule

module child;
  initial begin
    #1;
    $display("%0d", x.s.m);
  end
endmodule

module mid;
  other x();
  child c();
endmodule

module top;
  full x();
  mid m();
endmodule
