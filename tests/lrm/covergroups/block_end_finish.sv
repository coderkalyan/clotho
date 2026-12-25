// end is a block's finish time (9.3.3): for join_any when the first statement
// has finished, for join_none at once. An empty block has both events.
module top;
  bit [1:0] n, m, x;
  covergroup end_any @@(end top.any);
    is1: coverpoint n { bins b = {1}; }
    others: coverpoint n { bins b = {0, 2, 3}; }
  endgroup
  covergroup end_none @@(end top.none);
    is1: coverpoint m { bins b = {1}; }
    others: coverpoint m { bins b = {0, 2, 3}; }
  endgroup
  covergroup begin_empty @@(begin top.empty);
    is1: coverpoint x { bins b = {1}; }
  endgroup
  covergroup end_empty @@(end top.empty);
    is1: coverpoint x { bins b = {1}; }
  endgroup
  end_any ca = new;
  end_none cn = new;
  begin_empty cb = new;
  end_empty ce = new;
  initial begin
    fork : any
      #10 n = 1;
      #20 n = 2;
    join_any
    n = 3;
    #20;
    m = 1;
    fork : none
      #10 m = 2;
    join_none
    m = 3;
    #20;
    x = 1;
    begin : empty
    end
    x = 2;
    $display("join_any: 1=%0.0f others=%0.0f", ca.is1.get_inst_coverage(), ca.others.get_inst_coverage());
    $display("join_none: 1=%0.0f others=%0.0f", cn.is1.get_inst_coverage(), cn.others.get_inst_coverage());
    $display("empty: begin=%0.0f end=%0.0f", cb.is1.get_inst_coverage(), ce.is1.get_inst_coverage());
  end
endmodule
