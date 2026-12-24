// 26.7: the names of std are directly available in any scope, a package included.
package p;
  semaphore keys = new(1);
  function bit take();
    return keys.try_get() > 0;
  endfunction
endpackage

module top;
  bit first, second;
  initial begin
    first = p::take();
    second = p::take();
    $display("take %b %b", first, second);
  end
endmodule
