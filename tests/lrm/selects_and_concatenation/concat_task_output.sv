// 4.9.7, 11.4.12: an output argument is copied out as by an assignment, so its
// actual can be a concatenation with a part-select in it.
module t;
  logic       c;
  logic [7:0] v = 8'h00;
  task automatic give(output logic [4:0] o);
    o = 5'b1_1010;
  endtask
  initial begin
    give({c, v[7:4]});
    $display("%b %b", c, v);
  end
endmodule
