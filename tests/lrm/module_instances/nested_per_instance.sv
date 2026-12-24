// 23.4: each instance of the outer module has its own implicit instance of the nested
// module, which sees the names of that instance.
module outer #(parameter int ID = 0);
  int v = ID * 10;
  module inner;
    initial #ID $display("ID=%0d v=%0d", ID, v);
  endmodule
endmodule

module top;
  outer #(1) a();
  outer #(2) b();
endmodule
