// 23.9: a gate instance cannot have the name of the net on its output.
module top;
  wire w;
  and w(w, 1'b1, 1'b1);

  initial begin
    #1;
    $display("done");
  end
endmodule
