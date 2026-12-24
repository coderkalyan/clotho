// 19.8.1: an overridden sample() can be passed the variables of an automatic function.
module t;
  covergroup cg with function sample (int v);
    cp: coverpoint v { bins b[] = {[0:3]}; }
  endgroup
  cg g = new;
  function automatic void f(int j);
    int d = j + 1;
    if (j > 0) f(j - 1);
    g.sample(d);
  endfunction
  initial begin
    f(2);
    $display("%0.2f", g.cp.get_inst_coverage());
  end
endmodule
