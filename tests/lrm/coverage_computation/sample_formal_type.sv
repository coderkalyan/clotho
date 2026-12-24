// 19.8.1: the coverpoint samples the formal, so the actual is converted to its type.
module t;
  int i = 5;
  covergroup cg with function sample (bit [1:0] v);
    cp: coverpoint v { bins one = {1}; }
  endgroup
  cg g = new;
  initial begin
    g.sample(i);
    $display("%0.2f", g.cp.get_inst_coverage());
  end
endmodule
