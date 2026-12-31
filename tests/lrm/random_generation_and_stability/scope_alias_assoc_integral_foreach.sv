// The loop variable takes the existing keys, which are sparse and include a
// negative one. aa[7] is a state variable.
module assoc_integral_foreach;
  int aa[int];
  int ok;

  initial begin
    aa[-5] = 900;
    aa[7] = 1007;
    aa[100] = 901;
    ok = std::randomize(aa[-5], aa[100]) with {
      foreach (aa[k]) aa[k] == 1000 + k;
    };
    $display("ok=%0d num=%0d aa[-5]=%0d aa[7]=%0d aa[100]=%0d", ok, aa.num(),
             aa[-5], aa[7], aa[100]);
  end
endmodule
