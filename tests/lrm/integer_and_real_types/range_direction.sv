// 6.9.1: the left bound addresses the most significant bit, whichever is larger.
module top;
  logic [3:0] desc;
  logic [0:3] asc;
  initial begin
    desc = 4'b1000;
    asc = 4'b1000;
    $display("descending %b %b", desc[3], desc[0]);
    $display("ascending %b %b", asc[0], asc[3]);
    $display("equal %b", desc == asc);
  end
endmodule
