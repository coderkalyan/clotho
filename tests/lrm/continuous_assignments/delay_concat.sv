// A delayed assignment to a concatenation has one pending update, not one for each part.
module top;
  logic [4:0] d;
  wire nco;
  wire [3:0] ns;
  logic vco;
  logic [3:0] vs;
  assign #10 {nco, ns} = d;
  assign #10 {vco, vs} = d;

  task show;
    $display("%0d net  co=%b s=%b", $time, nco, ns);
    $display("%0d var  co=%b s=%b", $time, vco, vs);
  endtask

  initial begin
    d = 5'b10000;
    #40 d = 5'b00000;
    #4 d = 5'b00001;
    #7 show;
    #4 show;
  end
endmodule
