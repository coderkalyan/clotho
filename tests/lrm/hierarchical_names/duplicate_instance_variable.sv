// 23.9: a module instance cannot have the name of a variable of the same module.
module leaf;
endmodule

module top;
  int u;
  leaf u();

  initial begin
    #1;
    $display("done");
  end
endmodule
