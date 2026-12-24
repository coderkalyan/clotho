// 23.10.4.1: the instance exists but has no parameter of that name, so the target never resolves.
module leaf;
  parameter int P = 0;
endmodule
module top;
  leaf u();
  defparam u.Z = 1;
endmodule
