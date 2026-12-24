// 6.8, 8.9: a static property is initialized once before the initial procedures,
// even if nothing reads it, and only once if several modules do. The counters
// have no initializers, as nothing orders theirs against those of a class.
package p;
  int unread_count, read_count;

  function automatic bit note_unread();
    unread_count = unread_count + 1;
    return 1'b1;
  endfunction

  function automatic int note_read();
    read_count = read_count + 1;
    return 5;
  endfunction

  class Unread;
    local static bit done = note_unread();
  endclass

  class Shared;
    static int n = note_read();
  endclass
endpackage

module reader;
  import p::*;
  int sum;
  initial begin
    sum = Shared::n;
    sum = sum + Shared::n;
  end
endmodule

module top;
  int module_count;

  function automatic bit note();
    module_count = module_count + 1;
    return 1'b1;
  endfunction

  class Unread;
    local static bit done = note();
  endclass

  reader r1();
  reader r2();

  initial begin
    $display("package class %0d", p::unread_count);
    $display("module class %0d", module_count);
    $display("read by two modules %0d", p::read_count);
    #1;
    $display("after the reads %0d", p::read_count);
  end
endmodule
