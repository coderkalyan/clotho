// In a package %m starts with the package and "::", not with the caller, for a
// function and for a method of a class of the package.
package pk;
  function automatic void fn();
    $display("function %m");
  endfunction
  class Item;
    function void who();
      $display("method %m");
    endfunction
  endclass
endpackage

module top;
  initial begin : caller
    pk::Item i;
    pk::fn();
    i = new;
    i.who();
  end
endmodule
