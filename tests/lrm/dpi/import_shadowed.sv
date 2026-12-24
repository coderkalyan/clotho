// 35.5.4: an import defines its name only in the scope that contains it.
import "DPI-C" function int calc(int a);

module t;
  function int calc(int a);
    return a + 100;
  endfunction
  initial $display("calc=%0d", calc(1));
endmodule
