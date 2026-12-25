// 10.9, A.8.5: a member of a pattern on the left can be a part-select or a concatenation.
module top;
  logic [7:0] v [2] = '{8'hab, 8'hcd};
  logic [15:0] w = 16'h0000;
  logic [3:0] h, l;
  initial begin
    '{w[11:4], {h, l}} = v;
    $display("w=%h h=%h l=%h", w, h, l);
  end
endmodule
