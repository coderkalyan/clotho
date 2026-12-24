// 23.3.1: mid is not a top-level instance, so $root.mid names nothing.
module mid;
  int v = 1;
  initial begin
    #1;
    $display("%0d", $root.mid.v);
  end
endmodule

module top;
  mid m();
endmodule
