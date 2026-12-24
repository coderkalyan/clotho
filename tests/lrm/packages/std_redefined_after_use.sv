// 26.7, 26.3: a std name already referenced is imported into $unit and is not declared there later.
module top;
  semaphore s = new(1);
  initial $display("std %b", s.try_get() > 0);
endmodule

class semaphore; int n; endclass
