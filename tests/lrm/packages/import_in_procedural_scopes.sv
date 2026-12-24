// 26.3: an import belongs to the block, function or method that holds it.
package p;
  int x = 1;
endpackage

module top;
  int x = 5;
  class reader;
    function int get();
      import p::x;
      return x;
    endfunction
  endclass
  function int fetch();
    import p::*;
    return x;
  endfunction
  reader r = new;
  initial begin
    begin
      import p::x;
      $display("block %0d", x);
    end
    $display("after block %0d", x);
    $display("function %0d", fetch());
    $display("method %0d", r.get());
  end
endmodule
