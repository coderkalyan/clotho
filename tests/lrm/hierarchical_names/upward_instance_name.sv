// 23.8: an ancestor can be named by its instance name, from two levels below.
module leaf;
  initial begin
    #1;
    $display("%0d", m1.v);
  end
endmodule

module mid;
  leaf l();
endmodule

module outer;
  int v = 7;
  mid m();
endmodule

module top;
  outer m1();
endmodule
