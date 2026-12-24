// 23.9: a named block cannot have the name of a variable of the scope it stands in.
module top;
  int z;
  initial begin : z
    #1;
    $display("done");
  end
endmodule
