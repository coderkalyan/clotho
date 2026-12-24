// 23.8 c: the search goes up one level at a time and stops at the first match.
module leaf #(parameter int ID = 0);
  int v = ID;
endmodule

module child;
  initial begin
    #1;
    $display("%0d", x.v);
  end
endmodule

module mid;
  leaf #(2) x();
  child c();
endmodule

module top;
  leaf #(1) x();
  mid m();
endmodule
