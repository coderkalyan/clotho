// 19.7: detect_overlap can only be set in the covergroup or coverpoint definition.
module t;
  bit x;
  covergroup cg;
    a: coverpoint x;
  endgroup
  cg g;
  initial begin
    g = new;
    g.option.detect_overlap = 1;
  end
endmodule
