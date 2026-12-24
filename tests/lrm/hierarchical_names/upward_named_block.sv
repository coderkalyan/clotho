// 23.8, syntax 23-8: a named block can follow the module name.
module child;
  initial begin
    #1;
    $display("%0d", mid.blk.b);
  end
endmodule

module mid;
  child c();

  initial begin : blk
    int b;
    b = 5;
  end
endmodule

module top;
  mid m();
endmodule
