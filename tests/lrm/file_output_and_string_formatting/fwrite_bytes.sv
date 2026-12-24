// The characters of a string literal reach the file unchanged, including NUL and
// character 255.
module fwrite_bytes;
  integer f, ch;

  initial begin
    f = $fopen("file_output_and_string_formatting_fwrite_bytes.txt", "wb");
    $fwrite(f, "a\000b\377c");
    $fclose(f);
    f = $fopen("file_output_and_string_formatting_fwrite_bytes.txt", "rb");
    ch = $fgetc(f);
    while (ch != -1) begin
      $display("%0d", ch);
      ch = $fgetc(f);
    end
    $fclose(f);
    $display("end");
  end
endmodule
