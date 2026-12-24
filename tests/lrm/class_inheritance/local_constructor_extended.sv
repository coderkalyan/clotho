// 8.18, 8.17 note 1: a class with a local constructor cannot be extended, as the
// inserted super.new() would call it.
module t;
  class Single;
    int v;
    local function new();
      v = 6;
    endfunction
  endclass

  class Free extends Single; endclass
endmodule
