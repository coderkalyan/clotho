// 23.6: an instance select is an index of the declared range, not a position.
module leaf(input logic [3:0] id);
endmodule

module top;
  wire [11:0] up_ids = 12'hf01;
  wire [11:0] down_ids = 12'h543;
  wire [3:0] one_id = 4'h7;

  leaf up[-1:1](up_ids);
  leaf down[5:3](down_ids);
  leaf one[7:7](one_id);

  initial begin
    #1;
    $display("up[-1] %h", up[-1].id);
    $display("up[0] %h", up[0].id);
    $display("up[1] %h", up[1].id);
    $display("down[5] %h", down[5].id);
    $display("down[3] %h", down[3].id);
    $display("one[7] %h", one[7].id);
  end
endmodule
