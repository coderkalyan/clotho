// 23.7 a: s is a variable, so s.y is a select of it and never the path to instance s.
module leaf;
  int y = 1;
endmodule

module child;
  struct { int x; } s;
  initial begin
    #1;
    $display("%0d", s.y);
  end
endmodule

module top;
  leaf s();
  child c();
endmodule
