// 12.5.3: evaluation continues after a matching item is found, for unique and
// unique0. The order is free, so only the set of evaluated items is printed.
module top;
  int v = 5;
  int picked;
  logic [2:0] seen;

  function automatic int item(int id, int value);
    seen[id] = 1;
    return value;
  endfunction

  initial begin
    picked = -1;
    seen = '0;
    unique case (v)
      item(0, 5): picked = 0;
      item(1, 6): picked = 1;
      item(2, 7): picked = 2;
    endcase
    $display("unique: picked=%0d seen=%b", picked, seen);

    picked = -1;
    seen = '0;
    unique0 case (v)
      item(0, 5): picked = 0;
      item(1, 6): picked = 1;
      item(2, 7): picked = 2;
    endcase
    $display("unique0: picked=%0d seen=%b", picked, seen);
  end
endmodule
