// begin samples immediately before the first statement of a named block, and
// end immediately after its last.
module top;
  bit [2:0] x;
  covergroup at_begin @@(begin top.blk);
    is1: coverpoint x { bins b = {1}; }
    others: coverpoint x { bins b = {0, 2, 3, 4}; }
  endgroup
  covergroup at_end @@(end top.blk);
    is3: coverpoint x { bins b = {3}; }
    others: coverpoint x { bins b = {0, 1, 2, 4}; }
  endgroup
  at_begin b = new;
  at_end e = new;
  initial begin
    x = 1;
    begin : blk
      x = 2;
      x = 3;
    end
    x = 4;
    #1;
    $display("begin: 1=%0.0f others=%0.0f", b.is1.get_inst_coverage(), b.others.get_inst_coverage());
    $display("end: 3=%0.0f others=%0.0f", e.is3.get_inst_coverage(), e.others.get_inst_coverage());
  end
endmodule
