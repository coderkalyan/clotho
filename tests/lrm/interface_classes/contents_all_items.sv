interface class Shape #(int W = 8);
  typedef bit [W-1:0] word_t;
  parameter int SIDES = 4;
  localparam int AREA = W * SIDES;
  ;
  pure virtual function word_t next(input word_t a);
  pure virtual task run(input int n, output int total);
endclass : Shape

class Impl implements Shape#(4);
  virtual function Shape#(4)::word_t next(input Shape#(4)::word_t a);
    return a + 1;
  endfunction
  virtual task run(input int n, output int total);
    #5 total = n * 2;
  endtask
endclass

module top;
  Impl obj;
  Shape#(4) h;
  int total;
  initial begin
    obj = new;
    h = obj;
    $display("next(15)=%0d bits=%0d", h.next(15), $bits(h.next(15)));
    h.run(21, total);
    $display("total=%0d time=%0d", total, $time);
    $display("sides=%0d area=%0d", Shape#(4)::SIDES, Shape#(4)::AREA);
  end
endmodule
