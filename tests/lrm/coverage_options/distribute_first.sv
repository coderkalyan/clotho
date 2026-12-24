// 19.7.1, 19.5.1.1: distribute_first decides the bins of the instances constructed after
// it is assigned; an existing instance keeps its bins. Of 0 to 7 the expression keeps 0,
// 1, 2 and 7: <0,1,2> <7> if distributed first, <0,1> <2,7> if not.
module t;
  bit [2:0] v;
  covergroup cg;
    a: coverpoint v { bins b[2] = {[0:7]} with (item < 3 || item == 7); }
  endgroup
  cg before_, after_;
  initial begin
    before_ = new;
    cg::type_option.distribute_first = 1;
    after_ = new;
    v = 1;
    before_.sample();
    after_.sample();
    v = 2;
    before_.sample();
    after_.sample();
    $display("constructed before: %0.2f", before_.a.get_inst_coverage());
    $display("constructed after: %0.2f", after_.a.get_inst_coverage());
  end
endmodule
